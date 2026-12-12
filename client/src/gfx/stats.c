#include "gfx/stats.h"

#include <math.h>
#include <stdio.h>

#include "gfx/ui.h"

/* ---- Pixel icons -------------------------------------------------------------
 * One character per pixel; see ui_icon. '#' is always the ink outline. */

/* Three frames, played A B A C so it flickers and leans side to side. */
static const char *const FLAME_A[] = {
    ".....#......",
    "....#o#.....",
    "....#oo#.#..",
    "...#ooo##o#.",
    "..#oooyo#o#.",
    ".#oooyyyoo#.",
    ".#ooyywyyo#.",
    "#ooyywwwyoo#",
    "#ooyywwwyoo#",
    ".#ooyyyyoo#.",
    "..##oooo##..",
    "....####....",
};
static const char *const FLAME_B[] = {
    "...#........",
    "...#o#......",
    "...#oo#..#..",
    "..#ooo#.#o#.",
    "..#oooo#oo#.",
    ".#ooyoooyo#.",
    ".#oyyyyyoo#.",
    "#ooyywwyyoo#",
    "#ooywwwwyoo#",
    ".#ooyyyyoo#.",
    "..##oooo##..",
    "....####....",
};
static const char *const FLAME_C[] = {
    "......#.....",
    ".....#o#....",
    ".#..#oo#....",
    "#o#.#ooo#...",
    "#oo#oooo#...",
    "#ooyooyoo#..",
    ".#ooyyyyoo#.",
    "#ooyywwyyoo#",
    "#ooyywwwwyo#",
    ".#ooyyyyoo#.",
    "..##oooo##..",
    "....####....",
};
static const Color FLAME_COLORS[] = { { 30, 22, 38, 255 }, { 236, 104, 104, 255 }, { 255, 200, 92, 255 }, { 255, 244, 214, 255 } };
static const ui_icon FLAME[3] = {
    { FLAME_A, 12, "#oyw", FLAME_COLORS, "flame_a" },
    { FLAME_B, 12, "#oyw", FLAME_COLORS, "flame_b" },
    { FLAME_C, 12, "#oyw", FLAME_COLORS, "flame_c" },
};

static const char *const CROWN_ROWS[] = {
    ".#...#...#.",
    "#y#.#y#.#y#",
    "#yy#yyy#yy#",
    "#yyyyyyyyy#",
    "#yyryyyryy#",
    "#yyyyyyyyy#",
    "###########",
    "#ywywywywy#",
    "###########",
};
static const Color CROWN_COLORS[] = { { 30, 22, 38, 255 }, { 255, 200, 92, 255 }, { 236, 104, 104, 255 }, { 255, 244, 214, 255 } };
static const ui_icon CROWN = { CROWN_ROWS, 9, "#yrw", CROWN_COLORS, "crown" };

static const char *const SKULL_ROWS[] = {
    "..#######..",
    ".#wwwwwww#.",
    "#wwwwwwwww#",
    "#w##www##w#",
    "#w##www##w#",
    "#wwww#wwww#",
    ".#wwwwwww#.",
    "..#w#w#w#..",
    "..#######..",
};
static const Color SKULL_COLORS[] = { { 30, 22, 38, 255 }, { 214, 206, 255, 255 } };
static const ui_icon SKULL = { SKULL_ROWS, 9, "#w", SKULL_COLORS, "skull" };

/* A shield split down the middle, knight's color and samurai's: even. */
static const char *const SHIELD_ROWS[] = {
    "##########",
    "#llllcccc#",
    "#llllcccc#",
    "#llllcccc#",
    "#llllcccc#",
    ".#lllccc#.",
    ".#lllccc#.",
    "..#llcc#..",
    "...#lc#...",
    "....##....",
};
static const Color SHIELD_COLORS[] = { { 30, 22, 38, 255 }, { 150, 140, 255, 255 }, { 236, 104, 104, 255 } };
static const ui_icon SHIELD = { SHIELD_ROWS, 10, "#lc", SHIELD_COLORS, "shield" };

int stats_export_icons(const char *dir)
{
    return ui_icon_export(&FLAME[0], dir) && ui_icon_export(&FLAME[1], dir) && ui_icon_export(&FLAME[2], dir) &&
           ui_icon_export(&CROWN, dir) && ui_icon_export(&SKULL, dir) && ui_icon_export(&SHIELD, dir);
}

/* ---- Drawing ---------------------------------------------------------------- */

#define ICON_PX UI_PX

/* One column centered on cx. base = bottom of the icons: they share it so
 * different heights line up; the number and label go under it. */
/* How big a block is drawn: icon pixel size, text size, and where the
 * number and label sit under the icons' baseline. */
typedef struct { float px, text, num_y, label_y, base; } stats_look;
static const stats_look FULL = { ICON_PX, 14.0f, 8.0f, 30.0f, 32.0f };
static const stats_look COMPACT = { 2.0f, 10.0f, 6.0f, 21.0f, 34.0f };

static void stat(const ui_icon *icon, int value, int known, const char *label, Color c,
                 float cx, float base, const stats_look *k, float a)
{
    float iw = ui_icon_width(icon, k->px), ih = ui_icon_height(icon, k->px);
    char num[16];

    ui_icon_draw(icon, (Vector2){ cx - iw / 2.0f, base - ih }, k->px, a);
    if (known)
        snprintf(num, sizeof num, "%d", value);
    else
        snprintf(num, sizeof num, "-");
    ui_shadow_text(num, cx, base + k->num_y, k->text, c, a);
    ui_shadow_text(label, cx, base + k->label_y, k->text, (Color){ 200, 190, 230, 255 }, a);
}

/* Embers drifting up off the flame: single pixels that rise, sway and fade. */
static void embers(float cx, float base, float time, float px, float a)
{
    static const Color HOT[] = { { 255, 200, 92, 255 }, { 236, 104, 104, 255 }, { 255, 244, 214, 255 } };
    int i;
    for (i = 0; i < 4; i++) {
        float life = 0.9f + 0.25f * (float)i;
        float t = fmodf(time + (float)i * 0.37f, life) / life;          /* 0..1 over its rise */
        float x = cx + (float)((i * 5) % 7 - 3) * px + sinf(time * 5.0f + (float)i * 2.1f) * px;
        float y = base - 7.0f * px - t * 5.0f * px;   /* stays inside the panel */
        DrawRectangleRec((Rectangle){ floorf(x / px) * px, floorf(y / px) * px, px, px },
                         Fade(HOT[i % 3], a * (1.0f - t)));
    }
}

static void draw_block(const player_profile *p, Rectangle r, float time, const stats_look *k, float a)
{
    float col = r.width / 4.0f, base = r.y + k->base;
    int i;

    /* ~9 frames a second, A B A C. */
    stat(&FLAME[(const int[]){ 0, 1, 0, 2 }[(int)(time * 9.0f) % 4]], p->streak, p->known, "STRK", UI_GOLD,
         r.x + col * 0.5f, base, k, a);
    embers(r.x + col * 0.5f, base, time, k->px, a);
    stat(&CROWN,  p->wins,   p->known, "WINS", UI_LAVENDER, r.x + col * 1.5f, base, k, a);
    stat(&SHIELD, p->draws,  p->known, "DRAW", UI_CREAM,    r.x + col * 2.5f, base, k, a);
    stat(&SKULL,  p->losses, p->known, "LOSS", UI_CORAL,    r.x + col * 3.5f, base, k, a);
    /* Thin dividers between the columns. */
    for (i = 1; i < 4; i++)
        DrawRectangle((int)(r.x + col * (float)i), (int)r.y + 14, 2, (int)r.height - 28, Fade(WHITE, 0.10f * a));
}

void stats_draw(const player_profile *p, Rectangle r, float time, float a) { draw_block(p, r, time, &FULL, a); }

void stats_draw_compact(const player_profile *p, Rectangle r, float time, float a)
{
    draw_block(p, r, time, &COMPACT, a);
}
