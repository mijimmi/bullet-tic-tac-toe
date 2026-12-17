#include "scenes/intro.h"

#include <math.h>
#include <string.h>

#include "audio/sfx.h"
#include "gfx/backdrop.h"
#include "gfx/fx.h"
#include "raylib.h"
#include "rlgl.h"

#define PIX 3.0f   /* same chunky grid as the lightning */

/* ---- Timeline (seconds) ----------------------------------------------------- */

/* When each beat happens. The opening runs them all; after Play only the
 * X or only the O runs, on a shorter timeline (see intro_start). A beat
 * that doesn't happen is set to NEVER. */
typedef struct {
    float start;      /* where t begins (skips any lead-in) */
    float speed;      /* 1 = real time */
    float glint;      /* light catches the blade */
    float slash1;     /* top-left to bottom-right */
    float slash2;     /* top-right to bottom-left */
    float charge;     /* a target ring closes in where the hammer will land */
    float smash;
    float clash;      /* X and O flare together */
    float whiteout;
    float end;
} timeline;

#define NEVER 1.0e6f

static const timeline FULL = { 0.0f, 1.0f, 0.18f, 0.35f, 0.68f, 1.12f, 1.42f, 2.05f, 2.38f, 2.68f };
static const timeline X_ONLY = { 0.26f, 1.4f, 0.18f, 0.35f, 0.68f, NEVER, NEVER + 1.0f, NEVER, 1.05f, 1.35f };
static const timeline O_ONLY = { 0.12f, 1.4f, NEVER, NEVER, NEVER, 0.15f, 0.45f, NEVER, 1.10f, 1.40f };

static timeline beat;

#define GLINT_AT      (beat.glint)
#define SLASH1_AT     (beat.slash1)
#define SLASH2_AT     (beat.slash2)
#define SWEEP         0.09f   /* how long one cut takes to cross */
#define CHARGE_AT     (beat.charge)
#define SMASH_AT      (beat.smash)
#define CLASH_AT      (beat.clash)
#define WHITEOUT_AT   (beat.whiteout)
#define END_AT        (beat.end)

#define CENTER_X 320.0f
#define CENTER_Y 340.0f
#define O_RADIUS 112.0f       /* outer radius of the stamped circle */
#define O_THICK  34.0f

#define SLASH_PTS   48
#define MAX_CRACKS  48
#define CRACK_PTS   65
#define MAX_CHIPS   26
#define MAX_PARTS   320

/* ---- Palette ------------------------------------------------------------------ */

static const Color RED_DEEP   = { 60, 4, 18, 255 };
static const Color BLADE        = { 232, 40, 70, 255 };
static const Color RED_EMBER  = { 130, 16, 34, 255 };
static const Color RED_HOT    = { 255, 150, 130, 255 };
static const Color VIO_DEEP   = { 20, 12, 60, 255 };
static const Color VIO        = { 106, 88, 240, 255 };
static const Color VIO_SHADE  = { 60, 44, 170, 255 };
static const Color VIO_LIGHT  = { 200, 192, 255, 255 };
static const Color VIO_COLD   = { 50, 34, 120, 255 };
static const Color STONE[3]   = { { 110, 99, 130, 255 }, { 74, 66, 99, 255 }, { 52, 45, 69, 255 } };

typedef struct { Vector2 a, ctrl, b; float at; } slash;

typedef enum { PART_RED_SPARK, PART_VIO_SPARK, PART_DEBRIS, PART_EMBER } part_kind;

typedef struct {
    Vector2   pos, vel;
    float     age, life, size;
    part_kind kind;
    int       shade;
} particle;

/* A fracture in the ground. Radial ones are widest at the root (under the
 * ring) and taper to a hair; web ones join two radials and are thickest
 * in the middle. Each grows out after its own delay. */
typedef enum { CRACK_RADIAL, CRACK_WEB } crack_kind;

typedef struct {
    Vector2    p[CRACK_PTS];
    int        n;
    crack_kind kind;
    float      w0;            /* half-width at its widest, in layer pixels */
    float      delay, dur;    /* seconds after the smash: starts, then takes this long */
} crack;

typedef struct { Vector2 pos; float size; int shade; } chip;

static slash    slashes[2];
static crack    cracks[MAX_CRACKS];
static int      crack_n;
static chip     chips[MAX_CHIPS];
static particle parts[MAX_PARTS];

static float t;            /* intro time: stops during hitstop */
static float real_t;       /* wall time: shakes keep moving during hitstop */
static float hitstop;      /* > 0: the action freezes on an impact for a moment */
static float shake_amp, shake_until, shake_len;
static float flash_red, flash_white;
static int   fired[3];     /* slash 1 landed, slash 2 landed, smash */
static int   swung[2];     /* the blade has started each slash */
static int   overlay;      /* 1: drawn over the title (after Play), 0: on black */
static fx_layer layer;

/* ---- Helpers ------------------------------------------------------------------ */

/* Glows add light. On a see-through layer (overlay) that would undo its
 * premultiplied blending, so they're left out there. */
static void glow_begin(void) { if (!overlay) BeginBlendMode(BLEND_ADDITIVE); }
static void glow_end(void) { if (!overlay) EndBlendMode(); }

static float ease_out(float p) { p = 1.0f - fx_clamp01(p); return 1.0f - p * p * p; }

static Vector2 bez(const slash *s, float u)
{
    float v = 1.0f - u;
    return (Vector2){ v * v * s->a.x + 2 * v * u * s->ctrl.x + u * u * s->b.x,
                      v * v * s->a.y + 2 * v * u * s->ctrl.y + u * u * s->b.y };
}

static Vector2 bez_tangent(const slash *s, float u)
{
    Vector2 d = { 2 * (1 - u) * (s->ctrl.x - s->a.x) + 2 * u * (s->b.x - s->ctrl.x),
                  2 * (1 - u) * (s->ctrl.y - s->a.y) + 2 * u * (s->b.y - s->ctrl.y) };
    float l = sqrtf(d.x * d.x + d.y * d.y);
    return (Vector2){ d.x / l, d.y / l };
}

static void make_slash(slash *s, Vector2 a, Vector2 b, float bow, float at)
{
    float dx = b.x - a.x, dy = b.y - a.y, l = sqrtf(dx * dx + dy * dy);
    s->a = a;
    s->b = b;
    s->ctrl = (Vector2){ (a.x + b.x) / 2 - dy / l * bow, (a.y + b.y) / 2 + dx / l * bow };
    s->at = at;
}

static void shake(float amp, float len)
{
    shake_amp = amp;
    shake_len = len;
    shake_until = real_t + len;
}

static particle *new_part(void)
{
    int i;
    for (i = 0; i < MAX_PARTS; i++)
        if (parts[i].age >= parts[i].life)
            return &parts[i];
    return NULL;
}

static void spawn(part_kind kind, Vector2 pos, Vector2 vel, float life, float size)
{
    particle *p = new_part();
    if (!p)
        return;
    p->kind = kind;
    p->pos = pos;
    p->vel = vel;
    p->age = 0.0f;
    p->life = life;
    p->size = size;
    p->shade = (int)(fx_rand() * 3.0f) % 3;
}

/* ---- Events ------------------------------------------------------------------- */

static void slash_lands(const slash *s)
{
    int i;
    flash_red = 1.0f;
    hitstop = 0.06f;
    shake(9.0f, 0.25f);
    for (i = 0; i < 44; i++) {
        float u = fx_range(0.05f, 0.95f);
        Vector2 p = bez(s, u), tg = bez_tangent(s, u), n = { -tg.y, tg.x };
        float side = fx_sign(), sp = fx_range(150.0f, 520.0f), along = fx_range(-0.6f, 0.9f);
        spawn(PART_RED_SPARK, p, (Vector2){ (n.x * side + tg.x * along) * sp, (n.y * side + tg.y * along) * sp },
              fx_range(0.3f, 0.8f), 1.0f);
    }
    for (i = 0; i < 12; i++) {
        Vector2 p = bez(s, fx_range(0.1f, 0.9f));
        spawn(PART_EMBER, p, (Vector2){ fx_range(-30.0f, 30.0f), fx_range(-90.0f, -30.0f) }, fx_range(0.8f, 1.6f), 1.0f);
    }
}

static crack *add_crack(crack_kind kind, const Vector2 *ctrl, int n_ctrl, float jag, float w0, float delay, float dur)
{
    crack *c;
    if (crack_n >= MAX_CRACKS)
        return NULL;
    c = &cracks[crack_n++];
    memcpy(c->p, ctrl, sizeof(Vector2) * (size_t)n_ctrl);
    c->n = fx_displace(c->p, n_ctrl, CRACK_PTS, jag, 16.0f, 0.42f);
    c->kind = kind;
    c->w0 = w0;
    c->delay = delay;
    c->dur = dur;
    return c;
}

/* Half-width of crack c at point k, in layer pixels. */
static float crack_r(const crack *c, int k)
{
    float u = (float)k / (float)(c->n - 1);
    if (c->kind == CRACK_WEB)
        return c->w0 * powf(sinf(PI * u), 0.6f);
    return c->w0 * powf(1.0f - u, 1.15f);
}

/* The point of crack c closest to distance r from the impact. */
static int crack_at_radius(const crack *c, float r)
{
    int k, best = 0;
    float best_d = 1e9f;
    for (k = 0; k < c->n; k++) {
        float dx = c->p[k].x - CENTER_X, dy = c->p[k].y - CENTER_Y;
        float d = fabsf(sqrtf(dx * dx + dy * dy) - r);
        if (d < best_d) { best_d = d; best = k; }
    }
    return best;
}

/* The ground breaks: radial fractures rooted under the ring, forks off
 * them, then a web of jagged rings joining neighbours, like a cracked floor. */
static void break_ground(void)
{
    enum { MAINS = 9 };
    int mains[MAINS], i, j;
    float root = O_RADIUS - O_THICK * 0.55f;   /* hidden under the ring */

    crack_n = 0;
    for (i = 0; i < MAINS; i++) {
        float a = ((float)i + fx_range(-0.3f, 0.3f)) / MAINS * 2.0f * PI;
        float len = fx_range(170.0f, 330.0f);
        Vector2 ctrl[3] = {
            { CENTER_X + cosf(a) * root, CENTER_Y + sinf(a) * root },
            { 0, 0 },
            { CENTER_X + cosf(a) * (root + len), CENTER_Y + sinf(a) * (root + len) },
        };
        /* A slight bend so they don't run dead straight. */
        float bend = fx_range(-0.12f, 0.12f), mid = root + len * 0.5f;
        ctrl[1] = (Vector2){ CENTER_X + cosf(a + bend) * mid, CENTER_Y + sinf(a + bend) * mid };
        mains[i] = crack_n;
        add_crack(CRACK_RADIAL, ctrl, 3, len * 0.12f, fx_range(2.6f, 3.4f), fx_range(0.0f, 0.03f), fx_range(0.16f, 0.24f));
    }

    /* Forks: split off partway, thinner, angled away. */
    for (i = 0; i < MAINS; i++) {
        int forks = fx_rand() < 0.6f ? 2 : 1;
        for (j = 0; j < forks; j++) {
            const crack *m = &cracks[mains[i]];
            float u = fx_range(0.3f, 0.7f);
            int k = (int)(u * (float)(m->n - 1));
            Vector2 from = m->p[k];
            float a = atan2f(from.y - CENTER_Y, from.x - CENTER_X) + fx_sign() * fx_range(0.35f, 0.75f);
            float len = fx_range(50.0f, 130.0f);
            Vector2 ctrl[2] = { from, { from.x + cosf(a) * len, from.y + sinf(a) * len } };
            add_crack(CRACK_RADIAL, ctrl, 2, len * 0.14f, crack_r(m, k) * 0.8f + 0.3f,
                      m->delay + m->dur * u * 0.6f, fx_range(0.1f, 0.16f));
        }
    }

    /* Web: jagged rings between neighbouring radials, close in and farther out. */
    for (j = 0; j < 2; j++) {
        float base = O_RADIUS + (j == 0 ? fx_range(40.0f, 60.0f) : fx_range(105.0f, 135.0f));
        for (i = 0; i < MAINS; i++) {
            const crack *m1 = &cracks[mains[i]], *m2 = &cracks[mains[(i + 1) % MAINS]];
            float r1 = base * fx_range(0.92f, 1.08f), r2 = base * fx_range(0.92f, 1.08f);
            Vector2 a = m1->p[crack_at_radius(m1, r1)], b = m2->p[crack_at_radius(m2, r2)];
            float aa = atan2f(a.y - CENTER_Y, a.x - CENTER_X), ab = atan2f(b.y - CENTER_Y, b.x - CENTER_X);
            float am, rm = (r1 + r2) / 2.0f * fx_range(1.0f, 1.08f);
            Vector2 ctrl[3];
            if (fx_rand() < (j == 0 ? 0.25f : 0.45f))
                continue;   /* leave gaps so it isn't a perfect web */
            if (ab < aa)
                ab += 2.0f * PI;
            am = (aa + ab) / 2.0f;
            ctrl[0] = a;
            ctrl[1] = (Vector2){ CENTER_X + cosf(am) * rm, CENTER_Y + sinf(am) * rm };
            ctrl[2] = b;
            add_crack(CRACK_WEB, ctrl, 3, rm * 0.06f, j == 0 ? 0.9f : 0.65f,
                      0.12f + 0.06f * (float)j + fx_range(0.0f, 0.06f), fx_range(0.08f, 0.14f));
        }
    }

    /* Rubble kicked up around the rim, left lying there. */
    for (i = 0; i < MAX_CHIPS; i++) {
        float a = fx_range(0.0f, 2.0f * PI), r = O_RADIUS + fx_range(2.0f, 20.0f);
        chips[i].pos = (Vector2){ CENTER_X + cosf(a) * r, CENTER_Y + sinf(a) * r };
        chips[i].size = fx_rand() < 0.3f ? 3.0f : (fx_rand() < 0.6f ? 2.0f : 1.0f);
        chips[i].shade = (int)(fx_rand() * 3.0f) % 3;
    }
}

static void smash_lands(void)
{
    const Vector2 c = { CENTER_X, CENTER_Y };
    int i;

    sfx_play(SFX_SMASH);
    flash_white = 1.0f;
    hitstop = 0.12f;
    shake(18.0f, 0.5f);

    break_ground();

    for (i = 0; i < 50; i++) {
        float a = fx_range(0.0f, 2.0f * PI), sp = fx_range(200.0f, 620.0f);
        Vector2 p = { c.x + cosf(a) * O_RADIUS, c.y + sinf(a) * O_RADIUS };
        spawn(PART_DEBRIS, p, (Vector2){ cosf(a) * sp, sinf(a) * sp - fx_range(60.0f, 220.0f) },
              fx_range(0.6f, 1.2f), fx_rand() < 0.35f ? 2.0f : 1.0f);
    }
    for (i = 0; i < 44; i++) {
        float a = fx_range(0.0f, 2.0f * PI), sp = fx_range(220.0f, 700.0f);
        Vector2 p = { c.x + cosf(a) * (O_RADIUS - 10.0f), c.y + sinf(a) * (O_RADIUS - 10.0f) };
        spawn(PART_VIO_SPARK, p, (Vector2){ cosf(a) * sp, sinf(a) * sp }, fx_range(0.25f, 0.7f), 1.0f);
    }
}

/* ---- Public: lifecycle + update ---------------------------------------------- */

void intro_start(intro_mode mode)
{
    beat = mode == INTRO_X ? X_ONLY : (mode == INTRO_O ? O_ONLY : FULL);
    overlay = mode != INTRO_FULL;
    t = real_t = hitstop = 0.0f;
    t = beat.start;
    shake_amp = shake_until = shake_len = 0.0f;
    flash_red = flash_white = 0.0f;
    memset(fired, 0, sizeof fired);
    memset(swung, 0, sizeof swung);
    memset(parts, 0, sizeof parts);
    crack_n = 0;
    make_slash(&slashes[0], (Vector2){ 128.0f, 150.0f }, (Vector2){ 512.0f, 530.0f }, 36.0f, SLASH1_AT);
    make_slash(&slashes[1], (Vector2){ 512.0f, 150.0f }, (Vector2){ 128.0f, 530.0f }, -36.0f, SLASH2_AT);
}

void intro_unload(void) { fx_layer_unload(&layer); }

int intro_update(float dt)
{
    float step;
    int i, key;

    /* Skip on any click or key (except F11, which toggles fullscreen). Typed
     * characters are swallowed so they don't end up in the name box. */
    while (GetCharPressed() != 0) {}
    while ((key = GetKeyPressed()) != 0)
        if (key != KEY_F11)
            return 1;
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
        return 1;

    dt *= beat.speed;   /* everything (cuts, freezes, flashes, sparks) at the same pace */
    real_t += dt;
    if (hitstop > 0.0f) {
        hitstop -= dt;
        step = 0.0f;
    } else {
        step = dt;
    }
    t += step;

    if (!swung[0] && t >= SLASH1_AT) { swung[0] = 1; sfx_play(SFX_SLASH); }
    if (!swung[1] && t >= SLASH2_AT) { swung[1] = 1; sfx_play_at(SFX_SLASH, 1.0f, 0.92f); }
    if (!fired[0] && t >= SLASH1_AT + SWEEP) { fired[0] = 1; slash_lands(&slashes[0]); }
    if (!fired[1] && t >= SLASH2_AT + SWEEP) { fired[1] = 1; slash_lands(&slashes[1]); }
    if (!fired[2] && t >= SMASH_AT)          { fired[2] = 1; smash_lands(); }

    flash_red = fmaxf(0.0f, flash_red - dt / 0.18f);
    flash_white = fmaxf(0.0f, flash_white - dt / 0.35f);

    for (i = 0; i < MAX_PARTS; i++) {
        particle *p = &parts[i];
        float g = p->kind == PART_DEBRIS ? 1100.0f : (p->kind == PART_EMBER ? -20.0f : 380.0f);
        float drag = p->kind == PART_DEBRIS ? 0.6f : 2.4f;
        if (p->age >= p->life)
            continue;
        p->age += step;
        p->vel.y += g * step;
        p->vel.x /= 1.0f + drag * step;
        p->vel.y /= 1.0f + drag * step;
        p->pos.x += p->vel.x * step;
        p->pos.y += p->vel.y * step;
    }

    return t >= END_AT;
}

/* ---- Drawing (pixel layer) ----------------------------------------------------- */

/* How hot the X burns: white-hot as it lands, cooling to embers, flaring
 * again when the hammer hits and when the two clash. */
static float slash_heat(const slash *s)
{
    float landed = t - (s->at + SWEEP);
    float k = landed < 0.0f ? 1.0f : fmaxf(0.32f, 1.0f - landed / 0.5f);
    if (t >= SMASH_AT)
        k = fmaxf(k, 0.9f - (t - SMASH_AT) / 0.4f);
    if (t >= CLASH_AT)
        k = fmaxf(k, 0.85f - (t - CLASH_AT) / 0.5f);
    return k;
}

/* One cut, sampled along its curve as far as the blade has got. */
typedef struct {
    Vector2 pts[SLASH_PTS + 1];
    float   rad[SLASH_PTS + 1];
    float   head, k;
    Color   body;
    int     on;
} cut_shape;

static void shape_cut(const slash *s, cut_shape *c)
{
    int i;
    c->on = t >= s->at;
    if (!c->on)
        return;
    c->head = ease_out((t - s->at) / SWEEP);
    c->k = slash_heat(s);
    c->body = fx_mix(RED_EMBER, BLADE, fx_clamp01((c->k - 0.3f) / 0.4f));
    for (i = 0; i <= SLASH_PTS; i++) {
        float u = c->head * (float)i / (float)SLASH_PTS;
        c->pts[i] = bez(s, u);
        c->rad[i] = 5.0f * powf(sinf(PI * u), 0.7f) + 0.4f;   /* thick in the middle, sharp at the tips */
    }
}

/* Where the two cuts cross (the closest pair of points), or 0 if they don't yet. */
static int crossing(const cut_shape *a, const cut_shape *b, Vector2 *at)
{
    float best = 1e9f;
    int i, j;
    for (i = 0; i <= SLASH_PTS; i++)
        for (j = 0; j <= SLASH_PTS; j++) {
            float dx = a->pts[i].x - b->pts[j].x, dy = a->pts[i].y - b->pts[j].y, d = dx * dx + dy * dy;
            if (d < best) {
                best = d;
                *at = (Vector2){ (a->pts[i].x + b->pts[j].x) / 2, (a->pts[i].y + b->pts[j].y) / 2 };
            }
        }
    return best < 64.0f;
}

/* Both cuts are inked one layer at a time across the pair: outlines, then
 * bodies, then hot edges, then cores. So the second cut's outline never
 * shows through the first: where they cross, the bodies merge into one
 * shape, and the crossing burns hotter than either. */
static void draw_slashes(void)
{
    cut_shape cuts[2];
    Vector2 x;
    int c, i, n = SLASH_PTS;

    shape_cut(&slashes[0], &cuts[0]);
    shape_cut(&slashes[1], &cuts[1]);

    for (c = 0; c < 2; c++)
        if (cuts[c].on)
            for (i = 0; i < n; i++) fx_ink(&layer, cuts[c].pts, i, i + 1, cuts[c].rad[i] + 1.6f, RED_DEEP);
    for (c = 0; c < 2; c++)
        if (cuts[c].on)
            for (i = 0; i < n; i++) fx_ink(&layer, cuts[c].pts, i, i + 1, cuts[c].rad[i], cuts[c].body);
    for (c = 0; c < 2; c++)
        if (cuts[c].on && cuts[c].k > 0.4f)
            for (i = 0; i < n; i++) fx_ink(&layer, cuts[c].pts, i, i + 1, cuts[c].rad[i] * 0.5f, RED_HOT);
    for (c = 0; c < 2; c++)
        if (cuts[c].on && cuts[c].k > 0.55f)
            fx_ink(&layer, cuts[c].pts, n / 12, n - n / 12, 0.5f, WHITE);

    /* The crossing: the two cuts' heat adds up there. */
    if (cuts[0].on && cuts[1].on && crossing(&cuts[0], &cuts[1], &x)) {
        float heat = fx_clamp01((cuts[0].k + cuts[1].k) * 0.6f);
        Vector2 q = fx_to(&layer, x);
        DrawCircleV(q, 3.2f, fx_mix(cuts[0].body, RED_HOT, heat));
        DrawCircleV(q, 1.6f, fx_mix(RED_HOT, WHITE, heat));
        glow_begin();
        DrawCircleGradient((int)q.x, (int)q.y, 16.0f, fx_alpha(RED_HOT, 0.45f * heat), fx_alpha(RED_HOT, 0.0f));
        glow_end();
    }

    for (c = 0; c < 2; c++) {
        const slash *s = &slashes[c];
        const cut_shape *cut = &cuts[c];
        if (!cut->on)
            continue;
        if (!overlay) {
            glow_begin();
            for (i = 0; i <= n; i += 4) {
                Vector2 q = fx_to(&layer, cut->pts[i]);
                DrawCircleGradient((int)q.x, (int)q.y, 12.0f, fx_alpha(BLADE, 0.35f * cut->k), fx_alpha(BLADE, 0.0f));
            }
            glow_end();
        }
        if (cut->head < 1.0f) {
            /* The blade's edge, racing ahead. */
            DrawCircleV(fx_to(&layer, cut->pts[n]), 3.0f, WHITE);
        } else {
            /* The cut keeps going past both ends for a moment, thin as a hair. */
            float p = (t - s->at - SWEEP) / 0.14f;
            if (p < 1.0f) {
                Vector2 ta = bez_tangent(s, 0.0f), tb = bez_tangent(s, 1.0f);
                float len = 110.0f * ease_out(p);
                Vector2 ext_a[2] = { s->a, { s->a.x - ta.x * len, s->a.y - ta.y * len } };
                Vector2 ext_b[2] = { s->b, { s->b.x + tb.x * len, s->b.y + tb.y * len } };
                fx_ink(&layer, ext_a, 0, 1, 0.5f, fx_alpha(WHITE, 1.0f - p));
                fx_ink(&layer, ext_b, 0, 1, 0.5f, fx_alpha(WHITE, 1.0f - p));
            }
        }
    }
}

/* A four-pointed glint where the blade first catches the light. */
static void draw_glint(void)
{
    float p = (t - GLINT_AT) / (SLASH1_AT - GLINT_AT);
    Vector2 c = fx_to_px(&layer, slashes[0].a);
    float s = 6.0f * sinf(PI * fx_clamp01(p));
    if (p <= 0.0f || p >= 1.0f)
        return;
    DrawLineV((Vector2){ c.x - s, c.y }, (Vector2){ c.x + s, c.y }, WHITE);
    DrawLineV((Vector2){ c.x, c.y - s * 1.4f }, (Vector2){ c.x, c.y + s * 1.4f }, WHITE);
    DrawPixelV((Vector2){ c.x - 0.5f, c.y - 0.5f }, RED_HOT);
}

/* Dashed ring closing in where the hammer will land. */
static void draw_charge(void)
{
    float p = (t - CHARGE_AT) / (SMASH_AT - CHARGE_AT);
    Vector2 c = fx_to(&layer, (Vector2){ CENTER_X, CENTER_Y });
    float r = (270.0f - 150.0f * ease_out(p)) / PIX;
    int i;
    if (p <= 0.0f || p >= 1.0f)
        return;
    for (i = 0; i < 20; i++) {
        float a0 = (float)i * 18.0f + t * 160.0f;
        DrawRing(c, r - 1.0f, r + 0.6f, a0, a0 + 10.0f, 4, fx_alpha(VIO_LIGHT, p));
    }
    DrawRing(c, r * 0.5f - 0.5f, r * 0.5f + 0.5f, 0.0f, 360.0f, 48, fx_alpha(VIO, p * 0.6f));
}

static void draw_shockwaves(void)
{
    Vector2 c = fx_to(&layer, (Vector2){ CENTER_X, CENTER_Y });
    int i;
    for (i = 0; i < 2; i++) {
        float p = (t - SMASH_AT - 0.08f * (float)i) / (0.55f + 0.15f * (float)i);
        float r, th;
        if (p <= 0.0f || p >= 1.0f)
            continue;
        r = (O_RADIUS + (430.0f + 120.0f * (float)i) * ease_out(p)) / PIX;
        th = 5.0f * (1.0f - p) + 1.0f;
        DrawRing(c, r - th, r, 0.0f, 360.0f, 96, fx_alpha(fx_mix(WHITE, VIO_LIGHT, p), 1.0f - p));
    }
    /* A ring of dust rolling out behind them. */
    {
        float p = (t - SMASH_AT) / 0.9f;
        if (p > 0.0f && p < 1.0f) {
            float r = (O_RADIUS + 20.0f + 150.0f * ease_out(p)) / PIX;
            for (i = 0; i < 60; i++) {
                float a = (float)i / 60.0f * 2.0f * PI;
                DrawPixelV((Vector2){ c.x + cosf(a) * r, c.y + sinf(a) * r * 0.96f }, fx_alpha(STONE[0], 0.8f * (1.0f - p)));
            }
        }
    }
}

/* How much of crack c has opened, 0..1. */
static float crack_open(const crack *c, float since)
{
    return ease_out((since - c->delay) / c->dur);
}

/* Ink every opened crack with one pass: shift moves it (canvas px), r_scale
 * and r_add size it. All cracks get each pass before the next, so where
 * they meet their insides merge instead of showing each other's edges. */
static void crack_pass(float since, Vector2 shift, float r_scale, float r_add, Color col)
{
    Vector2 tmp[CRACK_PTS];
    int i, k;
    for (i = 0; i < crack_n; i++) {
        const crack *c = &cracks[i];
        int upto = (int)(crack_open(c, since) * (float)(c->n - 1));
        if (upto < 1)
            continue;
        for (k = 0; k <= upto; k++)
            tmp[k] = (Vector2){ c->p[k].x + shift.x, c->p[k].y + shift.y };
        for (k = 0; k < upto; k++) {
            float r = crack_r(c, k) * r_scale + r_add;
            if (r > 0.15f)
                fx_ink(&layer, tmp, k, k + 1, r, col);
        }
    }
}

static void draw_cracks(void)
{
    static const Color GAP = { 8, 4, 20, 255 };
    float since = t - SMASH_AT;
    float heat = fmaxf(0.0f, 1.0f - since / 0.5f);
    Vector2 c = fx_to(&layer, (Vector2){ CENTER_X, CENTER_Y });
    int i;

    if (since < 0.0f)
        return;
    if (t >= CLASH_AT)
        heat = fmaxf(heat, 0.45f - (t - CLASH_AT) / 0.45f);

    /* The dent the ring is pressed into. */
    DrawRing(c, (O_RADIUS - 4.0f) / PIX, (O_RADIUS + 24.0f) / PIX, 0.0f, 360.0f, 72,
             fx_alpha((Color){ 30, 24, 52, 255 }, 0.8f * fx_clamp01(since / 0.08f)));
    DrawRing(c, (O_RADIUS + 22.0f) / PIX, (O_RADIUS + 25.0f) / PIX, 190.0f, 350.0f, 48, fx_alpha(STONE[1], 0.9f));

    /* Bevelled fractures: shaded lower edge, lit upper edge (warmer while
     * hot), dark gap, then the glow still in them. */
    crack_pass(since, (Vector2){ PIX, PIX }, 1.0f, 0.5f, STONE[2]);
    crack_pass(since, (Vector2){ -PIX, -PIX }, 1.0f, 0.5f, fx_mix(STONE[0], VIO_LIGHT, heat * 0.35f));
    crack_pass(since, (Vector2){ 0, 0 }, 1.0f, 0.0f, GAP);
    if (heat > 0.05f)
        crack_pass(since, (Vector2){ 0, 0 }, 0.45f, 0.0f,
                   fx_alpha(heat > 0.6f ? VIO_LIGHT : (heat > 0.3f ? VIO : VIO_COLD), fx_clamp01(heat * 1.6f)));

    if (!overlay && heat > 0.05f) {
        glow_begin();
        for (i = 0; i < crack_n; i++) {
            const crack *k = &cracks[i];
            int j, upto = (int)(crack_open(k, since) * (float)(k->n - 1));
            for (j = 0; j < upto; j += 8) {
                Vector2 q = fx_to(&layer, k->p[j]);
                DrawCircleGradient((int)q.x, (int)q.y, 4.0f + crack_r(k, j) * 2.0f,
                                   fx_alpha(VIO, 0.3f * heat), fx_alpha(VIO, 0.0f));
            }
        }
        glow_end();
    }

    /* White tips racing out while the cracks are still opening. */
    for (i = 0; i < crack_n; i++) {
        const crack *k = &cracks[i];
        float o = crack_open(k, since);
        int upto = (int)(o * (float)(k->n - 1));
        if (o > 0.0f && o < 1.0f && upto >= 1)
            fx_ink(&layer, k->p, upto > 2 ? upto - 2 : 0, upto, 0.5f, WHITE);
    }

    /* Rubble: lit on top. */
    for (i = 0; i < MAX_CHIPS; i++) {
        Vector2 q = fx_to_px(&layer, chips[i].pos);
        int sz = (int)chips[i].size;
        DrawRectangle((int)q.x, (int)q.y, sz, sz, STONE[chips[i].shade]);
        DrawRectangle((int)q.x, (int)q.y, sz, 1, STONE[0]);
    }
}

/* The circle the hammer leaves: slams down from big to size, white-hot
 * for an instant, then solid violet with a light rim. */
static void draw_o(void)
{
    float since = t - SMASH_AT;
    float e = ease_out(since / 0.11f);
    float s = 1.0f + 0.7f * (1.0f - e) * (1.0f - e) * (1.0f - e);
    float glow = fmaxf(0.0f, 1.0f - since / 0.5f);
    Vector2 c = fx_to(&layer, (Vector2){ CENTER_X, CENTER_Y });
    float ro = O_RADIUS * s / PIX, ri = (O_RADIUS - O_THICK) * s / PIX;

    if (since < 0.0f)
        return;
    if (t >= CLASH_AT)
        glow = fmaxf(glow, 0.8f - (t - CLASH_AT) / 0.5f);

    DrawRing(c, ri - 1.6f, ro + 1.6f, 0.0f, 360.0f, 72, VIO_DEEP);
    DrawRing(c, ri, ro, 0.0f, 360.0f, 72, since < 0.07f ? WHITE : fx_mix(VIO, VIO_LIGHT, glow * 0.6f));
    DrawRing(c, ro - 1.6f, ro - 0.6f, 200.0f, 340.0f, 48, VIO_LIGHT);      /* light along the top rim */
    DrawRing(c, ri, ri + 1.0f, 20.0f, 160.0f, 48, VIO_SHADE);              /* shade inside the bottom */

    if (!overlay) {
        glow_begin();
        DrawRing(c, ri - 6.0f, ro + 6.0f, 0.0f, 360.0f, 72, fx_alpha(VIO, 0.25f * glow));
        glow_end();
    }
}

static void draw_particles(void)
{
    int i;
    for (i = 0; i < MAX_PARTS; i++) {
        const particle *p = &parts[i];
        float k;
        if (p->age >= p->life)
            continue;
        k = 1.0f - p->age / p->life;
        if (p->kind == PART_DEBRIS) {
            Vector2 q = fx_to_px(&layer, p->pos);
            DrawRectangle((int)q.x, (int)q.y, (int)p->size, (int)p->size, fx_alpha(STONE[p->shade], fx_clamp01(k * 3.0f)));
        } else if (p->kind == PART_EMBER) {
            Vector2 q = fx_to_px(&layer, p->pos);
            if (fmodf(p->age * 13.0f + (float)i, 2.0f) < 1.4f)   /* embers flicker */
                DrawPixelV((Vector2){ q.x - 0.5f, q.y - 0.5f }, fx_alpha(k > 0.5f ? RED_HOT : BLADE, k * 1.5f));
        } else {
            /* A streak stretched by speed, hot at the head. */
            int red = p->kind == PART_RED_SPARK;
            float speed = fmaxf(0.001f, sqrtf(p->vel.x * p->vel.x + p->vel.y * p->vel.y));
            float len = fminf(9.0f, 1.0f + speed * 0.022f);
            Vector2 head = fx_to_px(&layer, p->pos);
            Vector2 u = { p->vel.x / speed, p->vel.y / speed };
            Vector2 mid = { floorf(head.x - u.x * len * 0.45f) + 0.5f, floorf(head.y - u.y * len * 0.45f) + 0.5f };
            Vector2 tail = { floorf(head.x - u.x * len) + 0.5f, floorf(head.y - u.y * len) + 0.5f };
            Color hot = red ? RED_HOT : VIO_LIGHT, cool = red ? BLADE : VIO;
            DrawLineV(tail, mid, red ? RED_DEEP : VIO_SHADE);
            DrawLineV(mid, head, k > 0.6f ? WHITE : (k > 0.3f ? hot : cool));
        }
    }
}

void intro_prerender(void)
{
    fx_layer_begin(&layer, backdrop_view(), PIX, overlay);
    draw_glint();
    draw_cracks();
    draw_slashes();
    draw_charge();
    draw_shockwaves();
    draw_o();
    draw_particles();
    fx_layer_end(&layer);
}

/* ---- On screen ---------------------------------------------------------------- */

void intro_draw(void)
{
    Rectangle v = backdrop_view();
    float amp = real_t < shake_until ? shake_amp * (shake_until - real_t) / shake_len : 0.0f;
    float white = fx_clamp01((t - WHITEOUT_AT) / (END_AT - WHITEOUT_AT));

    if (overlay)   /* darken the title a little so the cuts stand out */
        DrawRectangleRec(v, fx_alpha((Color){ 6, 2, 20, 255 }, 0.45f * fx_clamp01(t / 0.25f)));

    rlPushMatrix();
    rlTranslatef(sinf(real_t * 97.0f) * amp, cosf(real_t * 71.0f) * amp, 0.0f);
    fx_layer_draw(&layer);
    rlPopMatrix();
    if (flash_red > 0.0f)
        DrawRectangleRec(v, fx_alpha((Color){ 255, 60, 80, 255 }, 0.4f * flash_red));
    if (flash_white > 0.0f)
        DrawRectangleRec(v, fx_alpha(WHITE, 0.85f * flash_white));
    if (white > 0.0f)
        DrawRectangleRec(v, fx_alpha(WHITE, white));
}
