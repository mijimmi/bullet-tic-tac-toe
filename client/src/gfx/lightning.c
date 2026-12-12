#include "gfx/lightning.h"

#include <math.h>

#include "gfx/backdrop.h"
#include "gfx/fx.h"
#include "rlgl.h"

#define PIX          3.0f   /* canvas pixels per effect pixel: the chunky grid */
#define MAX_FORKS    10
#define FORK_PTS     33
#define MAX_SPARKS   160
#define MAX_CRACKLES 8
#define CRACKLE_PTS  17
#define STROKE_TIME  (7.0f / 30.0f)  /* one stroke's flicker lasts 7 frames at 30 fps */

/* Palette, dark to bright: deep violet halo, electric blue, icy white. */
static const Color HALO   = { 42, 27, 120, 255 };
static const Color COOL   = { 70, 48, 192, 255 };
static const Color BODY_F = { 88, 166, 255, 255 };   /* fork bodies, sparks cooling */
static const Color BODY   = { 158, 216, 255, 255 };  /* trunk body */
static const Color LIGHT  = { 88, 166, 255, 255 };   /* the glow it casts */

/* How bright a stroke is, frame by frame: a strike flickers, it doesn't fade. */
static const float FLICK[7] = { 1.0f, 0.72f, 0.3f, 0.95f, 0.5f, 0.8f, 0.22f };

typedef struct { Vector2 p[FORK_PTS]; int n; } fork_path;
typedef struct { Vector2 pos, vel; float age, life; } spark;
typedef struct { Vector2 p[CRACKLE_PTS]; int n; float age, life; } crackle;

static Vector2   trunk[FX_MAX_PTS];
static int       trunk_n;
static float     trunk_step;          /* canvas px between trunk points */
static float     gone_at[FX_MAX_PTS];    /* when each piece of the spent channel crumbles */
static fork_path forks[MAX_FORKS];
static int       fork_n;
static spark     sparks[MAX_SPARKS];
static crackle   crackles[MAX_CRACKLES];

static float since_strike = 99.0f;    /* seconds since the last strike began */
static float until_strike = 0.9f;     /* the first one lands as the logo finishes */
static int   restrike;                /* 1 if this strike gets a second stroke */
static float restrike_at;
static int   restruck;
static float pulse = -1.0f;           /* trunk index of a pulse running down, < 0 none */

static Rectangle last_view;
static fx_layer  layer;               /* the chunky pixel layer the bolt is inked on */

/* ---- Helpers --------------------------------------------------------------- */

static float stroke_level(float t)
{
    int f = (int)floorf(t * 30.0f);
    return (t < 0.0f || f >= 7) ? 0.0f : FLICK[f];
}

/* How bright the bolt is right now (0 = not striking). */
static float bolt_k(void)
{
    float k = stroke_level(since_strike);
    if (restruck) {
        float k2 = 0.7f * stroke_level(since_strike - restrike_at);
        if (k2 > k)
            k = k2;
    }
    return k;
}

static float strokes_end(void) { return (restrike ? restrike_at : 0.0f) + STROKE_TIME; }

/* ---- Shapes ---------------------------------------------------------------- */

static void make_trunk(void)
{
    Rectangle v = backdrop_view();
    float y0 = v.y - 12.0f, y1 = v.y + v.height + 12.0f;
    float worst = 0.0f;
    int i;

    trunk[0] = (Vector2){ backdrop_seam_x(y0), y0 };
    trunk[1] = (Vector2){ backdrop_seam_x(y1), y1 };
    trunk_n = fx_displace(trunk, 2, FX_MAX_PTS, (y1 - y0) * 0.07f, 5.0f, 0.55f);
    trunk_step = (y1 - y0) / (float)(trunk_n - 1);

    /* Keep it within 34 px of the straight seam so the O/X patterns never
     * cross it: squash the whole shape rather than clip it, so big swings
     * stay swings instead of turning into straight runs. */
    for (i = 0; i < trunk_n; i++)
        worst = fmaxf(worst, fabsf(trunk[i].x - backdrop_seam_x(trunk[i].y)));
    if (worst > 34.0f)
        for (i = 0; i < trunk_n; i++) {
            float base = backdrop_seam_x(trunk[i].y);
            trunk[i].x = base + (trunk[i].x - base) * 34.0f / worst;
        }
    last_view = v;
}

static void add_fork(Vector2 from, float angle, float len)
{
    fork_path *f;
    if (fork_n >= MAX_FORKS)
        return;
    f = &forks[fork_n++];
    f->p[0] = from;
    f->p[1] = (Vector2){ from.x + cosf(angle) * len, from.y + sinf(angle) * len };
    f->n = fx_displace(f->p, 2, FORK_PTS, len * 0.34f, 4.0f, 0.52f);
}

static void make_forks(void)
{
    int i, count = 3 + (int)(fx_rand() * 4.0f);
    fork_n = 0;
    for (i = 0; i < count; i++) {
        int at = (int)fx_range(trunk_n * 0.06f, trunk_n * 0.94f);
        int ahead = at + 4 < trunk_n ? at + 4 : trunk_n - 1;
        float dir = atan2f(trunk[ahead].y - trunk[at].y, trunk[ahead].x - trunk[at].x);
        float a = dir + (fx_rand() < 0.5f ? -1.0f : 1.0f) * fx_range(0.35f, 0.9f);
        float len = fx_range(30.0f, 100.0f);
        int before = fork_n;
        add_fork(trunk[at], a, len);
        /* Sometimes the fork splits again, shorter. */
        if (fork_n > before && fx_rand() < 0.4f) {
            fork_path *f = &forks[fork_n - 1];
            int j = f->n / 2;
            add_fork(f->p[j], a + (fx_rand() < 0.5f ? -1.0f : 1.0f) * fx_range(0.4f, 0.8f), len * fx_range(0.3f, 0.5f));
        }
    }
}

static void spawn_sparks(int count, float power)
{
    int i, made = 0;
    for (i = 0; i < MAX_SPARKS && made < count; i++) {
        spark *s = &sparks[i];
        float side;
        if (s->age < s->life)
            continue;
        side = fx_rand() < 0.5f ? -1.0f : 1.0f;
        s->pos = trunk[(int)(fx_rand() * (float)(trunk_n - 1))];
        s->vel = (Vector2){ side * fx_range(70.0f, 300.0f) * power, fx_range(-260.0f, 30.0f) * power };
        s->age = 0.0f;
        s->life = fx_range(0.25f, 0.7f);
        made++;
    }
}

static void spawn_crackle(void)
{
    int i;
    for (i = 0; i < MAX_CRACKLES; i++) {
        crackle *c = &crackles[i];
        Vector2 a;
        float ang, len;
        if (c->age < c->life)
            continue;
        a = trunk[(int)fx_range(trunk_n * 0.02f, trunk_n * 0.98f)];
        ang = (fx_rand() < 0.5f ? 0.0f : PI) + fx_range(-0.9f, 0.9f);
        len = fx_range(10.0f, 36.0f);
        c->p[0] = a;
        c->p[1] = (Vector2){ a.x + cosf(ang) * len, a.y + sinf(ang) * len };
        c->n = fx_displace(c->p, 2, CRACKLE_PTS, len * 0.45f, 3.0f, 0.5f);
        c->age = 0.0f;
        c->life = fx_range(0.04f, 0.12f);
        return;
    }
}

static void strike(void)
{
    int i;
    make_trunk();
    make_forks();
    since_strike = 0.0f;
    restrike = fx_rand() < 0.55f;
    restrike_at = fx_range(0.26f, 0.34f);
    restruck = 0;
    pulse = -1.0f;
    /* The spent channel crumbles in pieces, mostly from the top down. */
    for (i = 0; i < trunk_n; i++)
        gone_at[i] = 0.7f + 0.8f * (0.55f * fx_rand() + 0.45f * (float)i / (float)(trunk_n - 1));
    spawn_sparks(46, 1.0f);
    until_strike = fx_range(1.8f, 3.2f);
}

/* ---- Public: lifecycle ----------------------------------------------------- */

void lightning_init(void)
{
    fx_seed((unsigned)GetRandomValue(1, 1 << 30));
    make_trunk();
}

void lightning_unload(void)
{
    fx_layer_unload(&layer);
}

const Vector2 *lightning_seam(int *count)
{
    *count = trunk_n;
    return trunk;
}

void lightning_shift(float dx)
{
    int i, j;
    for (i = 0; i < trunk_n; i++)
        trunk[i].x += dx;
    for (i = 0; i < fork_n; i++)
        for (j = 0; j < forks[i].n; j++)
            forks[i].p[j].x += dx;
    for (i = 0; i < MAX_CRACKLES; i++)
        for (j = 0; j < crackles[i].n; j++)
            crackles[i].p[j].x += dx;
    /* Sparks are already flying free: they stay where they are. */
}

void lightning_strike(void)
{
    strike();
}

void lightning_update(float dt)
{
    Rectangle v = backdrop_view();
    float charge;
    int i;

    /* The window changed shape: grow the seam to fit it. */
    if (fabsf(v.x - last_view.x) > 0.5f || fabsf(v.y - last_view.y) > 0.5f ||
        fabsf(v.width - last_view.width) > 0.5f || fabsf(v.height - last_view.height) > 0.5f)
        make_trunk();

    since_strike += dt;
    until_strike -= dt;
    if (until_strike <= 0.0f)
        strike();

    if (restrike && !restruck && since_strike >= restrike_at) {
        restruck = 1;
        for (i = 0; i < trunk_n; i++)   /* the second stroke takes a slightly shifted path */
            trunk[i].x += sinf(PI * (float)i / (float)(trunk_n - 1)) * 2.5f;
        spawn_sparks(20, 0.7f);
    }

    for (i = 0; i < MAX_SPARKS; i++) {
        spark *s = &sparks[i];
        if (s->age >= s->life)
            continue;
        s->age += dt;
        s->vel.y += 900.0f * dt;                      /* gravity */
        s->vel.x /= 1.0f + 2.2f * dt;                 /* drag */
        s->vel.y /= 1.0f + 2.2f * dt;
        s->pos.x += s->vel.x * dt;
        s->pos.y += s->vel.y * dt;
    }

    /* Crackles jump off the seam, more of them as the next strike charges. */
    for (i = 0; i < MAX_CRACKLES; i++)
        crackles[i].age += dt;
    charge = fx_clamp01(1.0f - until_strike / 0.6f);
    if (fx_rand() < dt * (5.0f + 22.0f * charge))
        spawn_crackle();

    /* Now and then a pulse of energy runs down the seam. */
    if (pulse < 0.0f && since_strike > 0.9f && until_strike > 0.35f && fx_rand() < dt * 0.9f)
        pulse = 0.0f;
    if (pulse >= 0.0f) {
        pulse += dt * 900.0f / trunk_step;
        if (pulse > (float)trunk_n + 20.0f)
            pulse = -1.0f;
    }
}

/* ---- Pixel layer ----------------------------------------------------------- */

static void draw_bolt(float k)
{
    int i;
    int forks_on = k >= 0.5f;
    float halo = k > 0.6f ? 2.1f : 1.6f, body = k > 0.6f ? 1.3f : 0.8f;

    /* Halos first, then bodies, then the core, so a fork never covers the trunk. */
    if (k > 0.6f)
        fx_ink(&layer, trunk, 0, trunk_n - 1, 3.2f, fx_alpha(HALO, 0.35f));
    fx_ink(&layer, trunk, 0, trunk_n - 1, halo, HALO);
    if (forks_on)
        for (i = 0; i < fork_n; i++)
            fx_ink(&layer, forks[i].p, 0, forks[i].n - 1, 1.1f, HALO);
    if (forks_on)
        for (i = 0; i < fork_n; i++)
            fx_ink(&layer, forks[i].p, 0, forks[i].n - 1, 0.5f, BODY_F);
    fx_ink(&layer, trunk, 0, trunk_n - 1, body, BODY);
    if (k > 0.3f)
        fx_ink(&layer, trunk, 0, trunk_n - 1, 0.5f, WHITE);
}

static void draw_cooling(void)
{
    float end = strokes_end(), after = since_strike - end;
    int i, pass;

    if (after < 0.0f || since_strike > 1.6f)
        return;
    for (pass = 0; pass < 2; pass++)
        for (i = 0; i < trunk_n - 1; i++) {
            float heat;
            if (since_strike >= gone_at[i])
                continue;
            heat = 1.0f - after / (gone_at[i] - end);
            if (pass == 0) {
                if (heat > 0.5f)
                    fx_ink(&layer, trunk, i, i + 1, 1.1f, fx_alpha(HALO, heat));
            } else {
                fx_ink(&layer, trunk, i, i + 1, 0.5f, heat > 0.7f ? BODY : (heat > 0.35f ? BODY_F : COOL));
            }
        }
}

static void draw_crackles(void)
{
    int i;
    for (i = 0; i < MAX_CRACKLES; i++) {
        const crackle *c = &crackles[i];
        float k;
        if (c->age >= c->life)
            continue;
        k = 1.0f - c->age / c->life;
        if (k > 0.45f)
            fx_ink(&layer, c->p, 0, c->n - 1, 1.1f, HALO);
        fx_ink(&layer, c->p, 0, c->n - 1, 0.5f, k > 0.5f ? BODY : BODY_F);
    }
}

static void draw_pulse(void)
{
    int head = (int)pulse;
    int tail = head - 18;
    if (pulse < 0.0f)
        return;
    if (head > trunk_n - 1)
        head = trunk_n - 1;
    if (tail >= head)
        return;
    fx_ink(&layer, trunk, tail, head, 1.1f, HALO);
    fx_ink(&layer, trunk, tail, head, 0.5f, BODY);
    if ((int)pulse < trunk_n)
        DrawCircleV(fx_to(&layer, trunk[head]), 1.4f, WHITE);
}

static void draw_sparks(void)
{
    int i;
    for (i = 0; i < MAX_SPARKS; i++) {
        const spark *s = &sparks[i];
        float k, speed, len;
        Vector2 head, mid, tail, u;
        if (s->age >= s->life)
            continue;
        k = 1.0f - s->age / s->life;
        speed = sqrtf(s->vel.x * s->vel.x + s->vel.y * s->vel.y);
        if (speed < 0.001f)
            speed = 0.001f;
        u = (Vector2){ s->vel.x / speed, s->vel.y / speed };
        len = fminf(9.0f, 1.0f + speed * 0.022f);    /* streak stretches with speed */
        head = fx_to_px(&layer, s->pos);
        tail = (Vector2){ floorf(head.x - u.x * len) + 0.5f, floorf(head.y - u.y * len) + 0.5f };
        mid = (Vector2){ floorf(head.x - u.x * len * 0.45f) + 0.5f, floorf(head.y - u.y * len * 0.45f) + 0.5f };
        DrawLineV(tail, mid, k > 0.5f ? HALO : COOL);
        DrawLineV(mid, head, k > 0.6f ? WHITE : (k > 0.3f ? BODY : BODY_F));
    }
}

void lightning_prerender(void)
{
    float k = bolt_k();

    fx_layer_begin(&layer, backdrop_view(), PIX, 1);
    fx_ink(&layer, trunk, 0, trunk_n - 1, 0.5f, fx_alpha(HALO, 0.45f));   /* the scar it always leaves */
    draw_cooling();
    draw_crackles();
    draw_pulse();
    if (k > 0.02f)
        draw_bolt(k);
    draw_sparks();
    fx_layer_end(&layer);
}

float lightning_energy(void) { return bolt_k(); }

/* ---- On screen ------------------------------------------------------------- */

void lightning_draw(void)
{
    float k = bolt_k();
    int i, j;

    /* A beat of shadow right before it strikes. */
    if (until_strike < 0.18f)
        DrawRectangleRec(layer.view, fx_alpha((Color){ 20, 10, 40, 255 }, 0.10f * (1.0f - until_strike / 0.18f)));

    fx_layer_draw(&layer);

    /* Light it casts, smooth on top of the pixels. */
    BeginBlendMode(BLEND_ADDITIVE);
    if (k > 0.02f) {
        for (i = 0; i < trunk_n; i += 4)
            DrawCircleGradient((int)trunk[i].x, (int)trunk[i].y, 30.0f, fx_alpha(LIGHT, 0.13f * k), fx_alpha(LIGHT, 0.0f));
        if (k >= 0.5f)
            for (i = 0; i < fork_n; i++)
                for (j = 0; j < forks[i].n; j += 4)
                    DrawCircleGradient((int)forks[i].p[j].x, (int)forks[i].p[j].y, 16.0f,
                                       fx_alpha(LIGHT, 0.10f * k), fx_alpha(LIGHT, 0.0f));
    }
    if (pulse >= 0.0f && (int)pulse < trunk_n)
        DrawCircleGradient((int)trunk[(int)pulse].x, (int)trunk[(int)pulse].y, 22.0f,
                           fx_alpha(LIGHT, 0.25f), fx_alpha(LIGHT, 0.0f));
    for (i = 0; i < MAX_SPARKS; i++)
        if (sparks[i].age < sparks[i].life)
            DrawCircleGradient((int)sparks[i].pos.x, (int)sparks[i].pos.y, 7.0f,
                               fx_alpha(LIGHT, 0.25f * (1.0f - sparks[i].age / sparks[i].life)), fx_alpha(LIGHT, 0.0f));
    EndBlendMode();

    /* The flash of a strike. */
    if (k > 0.02f)
        DrawRectangleRec(layer.view, fx_alpha(WHITE, 0.10f * k));
}
