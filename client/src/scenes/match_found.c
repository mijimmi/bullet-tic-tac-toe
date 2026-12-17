#include "scenes/match_found.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "raylib.h"
#include "rlgl.h"

#include "audio/sfx.h"
#include "gfx/backdrop.h"
#include "gfx/lightning.h"
#include "gfx/stats.h"
#include "gfx/ui.h"

#define BANNER_Y     54.0f
#define ROLL_START   0.45f     /* the coin is tossed */
#define SURGE_DELAY  0.10f     /* landing -> the sides start pushing */
#define STRUGGLE     0.40f     /* both sides shove before one gives */
#define SURGE        0.90f     /* the winner sweeps across */

#define COIN_X 320.0f
#define COIN_Y 438.0f
#define COIN_PX 4.0f     /* canvas px per coin pixel */
#define COIN_R  12.0f    /* coin radius, in coin pixels */

static const Rectangle YOU_CARD = { 15, 126, 273, 186 };   /* on the pixel grid, clear of the VS */
static const Rectangle FOE_CARD = { 351, 126, 273, 186 };
static const Rectangle READY_BTN = { 216, 580, 208, 56 };
static const Rectangle TIMER_BAR = { 216, 648, 207, 9 };   /* on the pixel grid */
#define AUTO_Y     672.0f
#define AUTO_SIZE  14.0f
#define AUTO_LABEL "AUTO-READY"

/* The two sides, in the backdrop's colors: the samurai's red X and the
 * knight's blue O. Four shades each for the pixel art, light to dark. */
typedef struct { Color light, hot, mid, dark; } side_colors;
static const side_colors X_COLORS = {
    { 255, 178, 170, 255 }, { 255, 104, 112, 255 }, { 206, 40, 74, 255 }, { 116, 14, 48, 255 }
};
static const side_colors O_COLORS = {
    { 196, 188, 255, 255 }, { 132, 118, 255, 255 }, { 78, 58, 206, 255 }, { 38, 24, 116, 255 }
};

static const side_colors *colors_of(char side) { return side == 'X' ? &X_COLORS : &O_COLORS; }
static char other(char side) { return side == 'X' ? 'O' : 'X'; }

static float clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }
static float ease_out_cubic(float t) { t = 1.0f - clamp01(t); return 1.0f - t * t * t; }
static float ease_in_out_cubic(float t)
{
    t = clamp01(t);
    return t < 0.5f ? 4.0f * t * t * t : 1.0f - powf(-2.0f * t + 2.0f, 3.0f) / 2.0f;
}

static Color fade(Color c, float a) { c.a = (unsigned char)((float)c.a * clamp01(a)); return c; }

static float land_time(const match_found *m) { return m->flip_end[m->flips - 1]; }
static int   landed(const match_found *m) { return m->time >= land_time(m); }

/* The AUTO-READY box, centered with its label under the timer. */
static Rectangle auto_box(void)
{
    Rectangle box = { 0, AUTO_Y, 20, 20 };
    Rectangle hit = ui_checkbox_rect(box, AUTO_LABEL, AUTO_SIZE);
    box.x = floorf((SCREEN_W - hit.width) / 2.0f);
    return box;
}

/* ---- Lifecycle ------------------------------------------------------------- */

int match_found_start(match_found *m, const char *text)
{
    char word[16], side, nick[TTT_MAX_NICK + 1];
    int rating, clock_ms, round = 1, i;
    float total = 0.0f, roll, at;

    /* The round number on the end is optional: without it, it's round 1. */
    if (sscanf(text, "%15s %c %16s %d %d %d", word, &side, nick, &rating, &clock_ms, &round) < 4 ||
        strcmp(word, "MATCH") != 0 || (side != 'X' && side != 'O'))
        return 0;

    memset(m, 0, sizeof *m);
    m->side = side;
    m->round = round < 1 ? 1 : round;
    strncpy(m->foe_nick, nick, TTT_MAX_NICK);
    m->foe_rating = rating;

    /* 9 to 12 turns, each a little slower than the last, over 1.3 to 1.55 s.
     * The count varies so the face it starts on doesn't tell you where it lands. */
    m->flips = GetRandomValue(9, 12);
    roll = 1.30f + 0.25f * (float)GetRandomValue(0, 100) / 100.0f;
    for (i = 0; i < m->flips; i++)
        total += powf(1.22f, (float)i);
    at = ROLL_START;
    for (i = 0; i < m->flips; i++) {
        at += roll * powf(1.22f, (float)i) / total;
        m->flip_end[i] = at;
    }
    if (m->round == 1)   /* later rounds are against the same foe */
        sfx_play(SFX_MATCH_FOUND);
    return 1;
}

void match_found_animate(match_found *m, float dt) { m->time += dt; }

/* The popup's sound, up for ready and down for not (AUTO-READY unticked). */
static void ready_sound(int ready) { sfx_play_at(SFX_POPUP, 1.3f, ready ? 1.3f : 0.75f); }

int match_found_update(match_found *m, float dt, int *auto_ready)
{
    int ticked = 0;
    float before = m->time, land = land_time(m);

    m->time += dt;
    if (before < ROLL_START && m->time >= ROLL_START)
        sfx_play(SFX_COIN_FLIP);
    if (before < land && m->time >= land)
        sfx_play(SFX_COIN_LAND);
    /* A strike as your side breaks through (none on the landing itself). */
    if (before < land + SURGE_DELAY + STRUGGLE && m->time >= land + SURGE_DELAY + STRUGGLE)
        lightning_strike();

    /* The last three seconds to ready up tick by, while the bar is red. */
    if (!(m->you_ready && m->foe_ready)) {
        int s;
        for (s = 1; s <= 3; s++)
            if (before < TTT_READY_MS / 1000.0f - (float)s && m->time >= TTT_READY_MS / 1000.0f - (float)s)
                sfx_play(SFX_TICK);
    }

    if (ui_pressed(ui_checkbox_rect(auto_box(), AUTO_LABEL, AUTO_SIZE))) {
        *auto_ready = !*auto_ready;
        ready_sound(*auto_ready);
        ticked = 1;
    }

    /* AUTO-READY waits for your color to finish taking the screen over. */
    if (landed(m) && !m->you_ready &&
        ((*auto_ready && m->time >= land + SURGE_DELAY + STRUGGLE + SURGE) || ui_pressed(READY_BTN))) {
        m->you_ready = 1;
        if (!ticked)   /* ticking the box just made the sound */
            ready_sound(1);
        return 1;
    }
    return 0;
}

void match_found_foe_ready(match_found *m)
{
    if (!m->foe_ready)
        sfx_play_at(SFX_POPUP, 0.9f, 1.1f);
    m->foe_ready = 1;
}

float match_found_takeover(const match_found *m)
{
    float sign = m->side == 'O' ? 1.0f : -1.0f;   /* O is the knight's side, on the left: it pushes right */
    float u = m->time - land_time(m) - SURGE_DELAY;

    if (u <= 0.0f)
        return 0.0f;
    if (u < STRUGGLE) {
        /* The loser shoves first, and the seam shudders. */
        float k = u / STRUGGLE;
        return sign * (-0.06f * sinf(k * PI) + 0.018f * sinf(u * 50.0f) * (1.0f - k));
    }
    return sign * ease_in_out_cubic((u - STRUGGLE) / SURGE);
}

/* ---- Drawing --------------------------------------------------------------- */

/* ---- Pixel art ------------------------------------------------------------
 * Everything here is drawn as square pixels of px canvas px, snapped to a
 * grid, with hard color steps and dithering instead of smooth gradients. */

/* Stable pseudo-random number in 0..1 for a pair of ints. */
static float hash(int a, int b)
{
    unsigned h = (unsigned)a * 374761393u + (unsigned)b * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return (float)(h & 0xFFFFFFu) / 16777215.0f;
}

static void pixel(float x, float y, float px, Color c, float a)
{
    DrawRectangleRec((Rectangle){ floorf(x / px) * px, floorf(y / px) * px, px, px }, fade(c, a));
}

/* Is (u, v) on the coin's symbol? u, v run -1..1 across the face. */
static int on_symbol(char face, float u, float v)
{
    if (face == 'X')
        return fabsf(u) < 0.46f && fabsf(v) < 0.46f && (fabsf(u - v) < 0.2f || fabsf(u + v) < 0.2f);
    {
        float d = sqrtf(u * u + v * v);
        return d > 0.2f && d < 0.46f;
    }
}

/* A pixel-art coin with an X or O on it, r coin pixels across the middle.
 * squash 1 = face on, near 0 = edge on. Lit from the top left: a light rim
 * there, a dark one bottom right, a groove inside the rim, and the face
 * hot at the top left, mid at the bottom right, dithered only where they meet. The symbol has a one-pixel ink shadow. */
static void draw_coin(char face, Vector2 c, float r, float squash, float px, float a)
{
    static const float BAYER[4] = { 0.125f, 0.625f, 0.875f, 0.375f };   /* 2x2 ordered dither */
    const side_colors *col = colors_of(face);
    float rx = fmaxf(r * squash, 1.0f), ry = r;
    float cx = floorf(c.x / px) * px, cy = floorf(c.y / px) * px;
    int n = (int)ceilf(r) + 2, ix, iy;

    if (r < 0.5f)
        return;
    for (iy = -n; iy < n; iy++)
        for (ix = -n; ix < n; ix++) {
            float x = (float)ix + 0.5f, y = (float)iy + 0.5f;
            float u = x / rx, v = y / ry, d;
            Color k;
            if (x * x / ((rx + 1.0f) * (rx + 1.0f)) + y * y / ((ry + 1.0f) * (ry + 1.0f)) > 1.0f)
                continue;
            d = sqrtf(u * u + v * v);
            if (d > 1.0f) {
                k = UI_INK;
            } else if (d > 0.8f) {
                float light = -(u + v) * 0.7f;   /* > 0 toward the top left */
                k = light > 0.3f ? col->light : (light < -0.3f ? col->dark : col->mid);
            } else if (d > 0.7f) {
                k = col->dark;
            } else if (on_symbol(face, u, v)) {
                k = UI_CREAM;
            } else if (on_symbol(face, u + 1.0f / rx, v - 1.0f / ry)) {
                k = UI_INK;   /* the symbol's shadow, one pixel down-left */
            } else {
                float shade = 0.5f - 0.55f * (u * 0.6f + v * 0.8f);   /* 1 top left .. 0 bottom right */
                if (shade > 0.62f)
                    k = col->hot;
                else if (shade < 0.38f)
                    k = col->mid;
                else
                    k = (shade - 0.38f) / 0.24f > BAYER[(ix & 1) + 2 * (iy & 1)] ? col->hot : col->mid;
            }
            DrawRectangleRec((Rectangle){ cx + (float)ix * px, cy + (float)iy * px, px, px }, fade(k, a));
        }
}

/* A filled pixel ellipse, rx x ry pixels. */
static void pixel_ellipse(Vector2 c, float rx, float ry, float px, Color col, float a)
{
    int ix, iy, nx = (int)ceilf(rx), ny = (int)ceilf(ry);
    float cx = floorf(c.x / px) * px, cy = floorf(c.y / px) * px;
    for (iy = -ny; iy < ny; iy++)
        for (ix = -nx; ix < nx; ix++) {
            float x = (float)ix + 0.5f, y = (float)iy + 0.5f;
            if (x * x / (rx * rx) + y * y / (ry * ry) <= 1.0f)
                DrawRectangleRec((Rectangle){ cx + (float)ix * px, cy + (float)iy * px, px, px }, fade(col, a));
        }
}

/* A four-point glint: a pixel with arms `arm` pixels long (the tips paler). */
static void glint(Vector2 c, int arm, float px, Color core, Color tip, float a)
{
    int i;
    pixel(c.x, c.y, px, core, a);
    for (i = 1; i <= arm; i++) {
        Color k = i == arm ? tip : core;
        pixel(c.x + (float)i * px, c.y, px, k, a);
        pixel(c.x - (float)i * px, c.y, px, k, a);
        pixel(c.x, c.y + (float)i * px, px, k, a);
        pixel(c.x, c.y - (float)i * px, px, k, a);
    }
}

/* A ring of pixels at radius rr that dissolves (pixels drop out) as k goes 0 -> 1. */
static void pixel_ring(Vector2 c, float rr, float px, Color col, float k, int seed)
{
    int steps = (int)(2.0f * PI * rr / px) + 1, i;
    for (i = 0; i < steps; i++) {
        float ang = (float)i / (float)steps * 2.0f * PI;
        if (hash(i, seed) < k)
            continue;
        pixel(c.x + cosf(ang) * rr, c.y + sinf(ang) * rr, px, col, 1.0f);
    }
}

/* While the coin spins: glints pop on its rim, one at a time. */
static void spin_glints(Vector2 c, float r_canvas, float t)
{
    int slot = (int)floorf(t * 9.0f);
    float k = t * 9.0f - (float)slot;    /* 0..1 through this glint's life */
    float ang = hash(slot, 7) * 2.0f * PI;
    Vector2 at = { c.x + cosf(ang) * r_canvas * 0.9f, c.y + sinf(ang) * r_canvas * 0.9f };
    glint(at, k < 0.5f ? 2 : 1, 3.0f, UI_CREAM, (Color){ 255, 220, 150, 255 }, 1.0f);
}

/* The landing, s seconds after: one ring in your color, a few sparks
 * hopping out, a puff of dust either side and one glint on the coin's
 * rim, the "ting". Everything is worked out from s, so nothing is stored. */
static void land_burst(Vector2 c, char side, float s)
{
    const side_colors *col = colors_of(side);
    const float px = 3.0f, coin = COIN_R * COIN_PX;
    int i;

    if (s < 0.0f)
        return;

    /* One ring, rolling out a little way and dissolving. */
    if (s < 0.4f) {
        float k = s / 0.4f;
        pixel_ring(c, coin + 6.0f + 60.0f * ease_out_cubic(k), px, col->hot, k, (int)(s * 30.0f));
    }

    /* A few sparks: short hops, cooling as they go. */
    for (i = 0; i < 10; i++) {
        float ang = hash(i, 1) * 2.0f * PI;
        float speed = 90.0f + 120.0f * hash(i, 2);
        float life = 0.25f + 0.2f * hash(i, 3);
        float k = s / life, x, y;
        Color kc;
        if (k >= 1.0f)
            continue;
        x = c.x + cosf(ang) * (coin * 0.8f + speed * s);
        y = c.y + sinf(ang) * (coin * 0.8f + speed * s) - 160.0f * s + 520.0f * s * s;
        kc = k < 0.25f ? UI_CREAM : (k < 0.5f ? col->light : (k < 0.8f ? col->hot : col->dark));
        pixel(x, y, px, kc, 1.0f);
        if (k < 0.3f)
            pixel(x + px, y, px, kc, 1.0f);
    }

    /* Dust: a small puff either side, rolling out and fading. */
    if (s < 0.35f) {
        float k = s / 0.35f;
        for (i = 0; i < 2; i++) {
            float dir = i == 0 ? -1.0f : 1.0f, r = 2.0f * (1.0f - k) + 0.6f;
            Vector2 at = { c.x + dir * (coin * 0.7f + 40.0f * ease_out_cubic(k)), c.y + coin + 6.0f - 6.0f * k };
            pixel_ellipse(at, r * 1.4f, r, px, (Color){ 220, 210, 240, 255 }, 0.7f * (1.0f - k));
        }
    }

    /* One glint on the rim, the ting. */
    {
        float k = (s - 0.08f) / 0.3f;
        Vector2 at = { c.x + coin * 0.62f, c.y - coin * 0.62f };
        if (k >= 0.0f && k < 1.0f)
            glint(at, k < 0.25f || k > 0.75f ? 1 : 3, px, UI_CREAM, col->light, 1.0f);
    }
}

/* "", ".", "..", "..." twice a second. */
static const char *dots(float time) { return "..." + (3 - (int)(time * 2.0f) % 4); }

static void draw_card(Rectangle r, const char *tag, const char *nick, int rating, int rating_known,
                      const player_profile *p, char side, float since_land, int ready,
                      float time, float a)
{
    /* Neutral plum until the coin lands, then the side's color. */
    Color accent = { 118, 92, 182, 255 };
    if (side)
        accent = ColorLerp(accent, colors_of(side)->hot, ease_out_cubic(since_land / 0.3f));

    ui_card(r, accent, 63.0f, time + r.x * 0.01f, a);
    /* YOU / FOE on a tab hanging off the top edge. */
    ui_tab((Rectangle){ r.x + 15.0f, r.y - 12.0f, 57.0f, 21.0f }, accent, tag, 12.0f, WHITE, a);
    {   /* Long names drop to the small font, then get shortened, clear of the coin. */
        char buf[32];
        const char *shown;
        float size = ui_fit_text(nick, r.width - 114.0f, 27.0f, buf, (int)sizeof buf, &shown);
        ui_shadow_text(shown, r.x + r.width / 2.0f, r.y + 18.0f + (27.0f - size) / 2.0f, size, WHITE, a);
    }
    /* The rating on a gold ribbon across the band's foot. */
    ui_ribbon(r.x + r.width / 2.0f, r.y + 51.0f, 126.0f, 21.0f, UI_GOLD,
              rating_known ? TextFormat("RATING %d", rating) : "RATING -", 10.0f, a);
    ui_well((Rectangle){ r.x + 9.0f, r.y + 84.0f, r.width - 18.0f, 93.0f }, (Color){ 0, 0, 0, 0 }, a);
    stats_draw_compact(p, (Rectangle){ r.x + 9.0f, r.y + 94.0f, r.width - 18.0f, 84.0f }, time, a);

    if (side) {
        float pop = 1.0f + 0.5f * (1.0f - ease_out_cubic(since_land / 0.3f));
        draw_coin(side, (Vector2){ r.x + r.width - 27.0f, r.y + 30.0f }, 8.0f * pop, 1.0f, 2.0f, a);
    }

    /* Ready or not, on a tab under the card. */
    ui_tab((Rectangle){ r.x + r.width / 2.0f - 75.0f, r.y + r.height + 12.0f, 150.0f, 24.0f },
           ready ? (Color){ 58, 160, 96, 255 } : (Color){ 30, 24, 50, 255 },
           ready ? "READY" : TextFormat("DECIDING%s", dots(time)), 12.0f,
           ready ? WHITE : (Color){ 170, 160, 200, 255 }, a);
}

void match_found_draw(const match_found *m, const player_profile *you, const player_profile *foe, int auto_ready)
{
    float t = m->time, land = land_time(m), since_land = t - land;
    float a = clamp01(t / 0.3f);
    int is_landed = landed(m);
    int i;

    backdrop_draw(t);

    /* Banner: slams down big and settles. */
    {
        float e = ease_out_cubic(t / 0.35f);
        float size = 44.0f + 34.0f * (1.0f - e);
        ui_shadow_text(m->round > 1 ? TextFormat("ROUND %d", m->round) : "MATCH FOUND!", SCREEN_W / 2.0f, BANNER_Y - (size - 44.0f) / 2.0f, size, UI_GOLD, e);
    }

    /* Cards slide in from their sides. */
    {
        float e = ease_out_cubic((t - 0.05f) / 0.4f);
        Rectangle yc = YOU_CARD, fc = FOE_CARD;
        yc.x -= 360.0f * (1.0f - e);
        fc.x += 360.0f * (1.0f - e);
        draw_card(yc, "YOU", you->nick, you->rating, you->known, you, is_landed ? m->side : 0,
                  since_land, m->you_ready, t, a);
        draw_card(fc, "FOE", m->foe_nick, m->foe_rating, 1, foe, is_landed ? other(m->side) : 0,
                  since_land, m->foe_ready, t, a);
    }
    {
        float e = ease_out_cubic((t - 0.3f) / 0.2f);
        ui_shadow_text("VS", SCREEN_W / 2.0f, YOU_CARD.y + 80.0f - 6.0f * (1.0f - e), 26.0f, UI_CREAM, e);
    }

    /* The coin. */
    {
        /* Turn it so it lands on your side: it starts on the face that many turns away. */
        char face = (m->flips % 2 == 0) ? m->side : other(m->side);
        float squash = 1.0f, lift = 0.0f, scale = 1.0f;
        float appear = ease_out_cubic((t - 0.25f) / 0.2f);

        if (t >= ROLL_START && !is_landed) {
            float prev = ROLL_START;
            for (i = 0; i < m->flips; i++) {
                if (t < m->flip_end[i]) {
                    float u = (t - prev) / (m->flip_end[i] - prev);
                    squash = fabsf(cosf(u * PI));
                    if (u >= 0.5f)
                        face = other(face);
                    break;
                }
                face = other(face);
                prev = m->flip_end[i];
            }
            lift = sinf((t - ROLL_START) / (land - ROLL_START) * PI) * 70.0f;   /* tossed up, falls back */
        } else if (is_landed) {
            face = m->side;
            scale = 1.0f + 0.1f * (1.0f - ease_out_cubic(since_land / 0.22f));   /* a small settle */
        }
        /* Its shadow on the ground, shrinking as it rises. */
        pixel_ellipse((Vector2){ COIN_X, COIN_Y + COIN_R * COIN_PX + 10.0f },
                      (COIN_R - 1.0f) * (1.0f - lift / 140.0f) * appear, 2.0f, COIN_PX, (Color){ 10, 4, 24, 255 }, 0.45f * a);
        draw_coin(face, (Vector2){ COIN_X, COIN_Y - lift }, COIN_R * scale * appear, squash, COIN_PX, a);
        if (t >= ROLL_START && !is_landed)
            spin_glints((Vector2){ COIN_X, COIN_Y - lift }, COIN_R * COIN_PX * squash, t);
        if (is_landed)
            land_burst((Vector2){ COIN_X, COIN_Y }, m->side, since_land);
    }

    /* What you got. */
    if (!is_landed) {
        ui_shadow_text(TextFormat("FLIPPING FOR SIDES%s", dots(t)), SCREEN_W / 2.0f, 512.0f, 14.0f,
                       UI_CREAM, clamp01((t - ROLL_START) / 0.2f));
    } else {
        float e = ease_out_cubic(since_land / 0.25f);
        float size = 34.0f + 6.0f * (1.0f - e);
        ui_shadow_text(TextFormat("YOU ARE %c", m->side), SCREEN_W / 2.0f, 506.0f - (size - 34.0f) / 2.0f,
                       size, colors_of(m->side)->hot, e);
        ui_shadow_text(m->side == 'X' ? "YOU MOVE FIRST" : "YOUR FOE MOVES FIRST", SCREEN_W / 2.0f, 551.0f,
                       14.0f, UI_CREAM, clamp01((since_land - 0.15f) / 0.25f));
    }

    /* READY: locked while the coin is in the air. */
    {
        Font font = ui_font();
        if (!is_landed)
            ui_button(READY_BTN, "READY", font, 30.0f, NULL, (Color){ 92, 86, 112, 255 }, (Color){ 56, 50, 76, 255 }, a * 0.6f);
        else if (m->you_ready && m->foe_ready)
            ui_button(READY_BTN, "FIGHT!", font, 30.0f, NULL, UI_GOLD, (Color){ 206, 120, 40, 255 }, a);
        else if (m->you_ready)
            ui_button(READY_BTN, TextFormat("WAITING%s", dots(t)), font, 24.0f, NULL,
                      (Color){ 58, 120, 84, 255 }, (Color){ 30, 74, 50, 255 }, a);
        else
            ui_button(READY_BTN, "READY", font, 30.0f, NULL, (Color){ 92, 200, 124, 255 }, (Color){ 36, 120, 70, 255 }, a);
    }

    /* Time left to ready up; it stops once both are in. */
    {
        float left = TTT_READY_MS / 1000.0f - t;
        float k = clamp01(left / (TTT_READY_MS / 1000.0f));
        if (m->you_ready && m->foe_ready)
            k = 1.0f;
        DrawRectangleRec((Rectangle){ TIMER_BAR.x - 3, TIMER_BAR.y + 3, TIMER_BAR.width, TIMER_BAR.height }, fade(UI_INK, a));
        DrawRectangleRec(TIMER_BAR, fade((Color){ 30, 24, 50, 230 }, a));
        DrawRectangleRec((Rectangle){ TIMER_BAR.x, TIMER_BAR.y, ui_snap(TIMER_BAR.width * k), TIMER_BAR.height },
                         fade(left < 3.0f && !(m->you_ready && m->foe_ready) ? UI_CORAL : UI_GOLD, a));
    }

    ui_checkbox_draw(auto_box(), AUTO_LABEL, AUTO_SIZE, auto_ready, a);
}
