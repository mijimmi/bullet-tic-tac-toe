#include "scenes/queue.h"

#include <math.h>
#include <stdio.h>

#include "raylib.h"

#include "gfx/backdrop.h"
#include "gfx/ui.h"


#define TITLE_Y   196.0f
#define NICK_Y    270.0f
#define FADE_IN   0.30f

static const Rectangle STATS = { 168, 322, 304, 84 };
static const Rectangle LEAVE = { 216, 448, 208, 58 };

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
    { FLAME_A, 12, "#oyw", FLAME_COLORS },
    { FLAME_B, 12, "#oyw", FLAME_COLORS },
    { FLAME_C, 12, "#oyw", FLAME_COLORS },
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
static const ui_icon CROWN = { CROWN_ROWS, 9, "#yrw", CROWN_COLORS };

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
static const ui_icon SKULL = { SKULL_ROWS, 9, "#w", SKULL_COLORS };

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
static const ui_icon SHIELD = { SHIELD_ROWS, 10, "#lc", SHIELD_COLORS };

/* A doorway with an arrow walking out of it. */
static const char *const EXIT_ROWS[] = {
    "#######.....",
    "#ddddd#.....",
    "#ddddd#.a...",
    "#ddddd#.aa..",
    "#dddaaaaaaa.",
    "#dkdaaaaaaaa",
    "#dddaaaaaaa.",
    "#ddddd#.aa..",
    "#ddddd#.a...",
    "#ddddd#.....",
    "#######.....",
};
static const Color EXIT_COLORS[] = { { 30, 22, 38, 255 }, { 122, 38, 92, 255 }, { 255, 200, 92, 255 }, { 255, 240, 226, 255 } };
static const ui_icon EXIT = { EXIT_ROWS, 11, "#dka", EXIT_COLORS };

/* ---- Drawing ---------------------------------------------------------------- */

static float clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

/* Text centered on cx with a hard ink shadow down-left, like the title's labels. */
static void shadow_text(const char *s, float cx, float y, float size, Color c, float a)
{
    Font font = GetFontDefault();
    float spacing = size / 10.0f;
    float shadow = fmaxf(2.0f, floorf(size / 13.0f));
    Vector2 m = MeasureTextEx(font, s, size, spacing);
    float x = floorf(cx - m.x / 2.0f);
    DrawTextEx(font, s, (Vector2){ x - shadow, y + shadow }, size, spacing, Fade(UI_INK, a));
    DrawTextEx(font, s, (Vector2){ x, y }, size, spacing, Fade(c, a));
}

#define ICON_PX 2.0f

/* Bottom of the icons: they share it so different heights line up. */
#define ICON_BASE (STATS.y + 32.0f)

static void stat(const ui_icon *icon, int value, int known, const char *label, Color c, float cx, float a)
{
    float iw = ui_icon_width(icon, ICON_PX), ih = (float)icon->height * ICON_PX;
    char num[16];

    ui_icon_draw(icon, (Vector2){ cx - iw / 2.0f, ICON_BASE - ih }, ICON_PX, a);
    if (known)
        snprintf(num, sizeof num, "%d", value);
    else
        snprintf(num, sizeof num, "-");
    shadow_text(num, cx, STATS.y + 38.0f, 20.0f, c, a);
    shadow_text(label, cx, STATS.y + 64.0f, 10.0f, (Color){ 200, 190, 230, 255 }, a);
}

/* Embers drifting up off the flame: single pixels that rise, sway and fade. */
static void embers(float cx, float time, float a)
{
    static const Color HOT[] = { { 255, 200, 92, 255 }, { 236, 104, 104, 255 }, { 255, 244, 214, 255 } };
    int i;
    for (i = 0; i < 4; i++) {
        float life = 0.9f + 0.25f * (float)i;
        float t = fmodf(time + (float)i * 0.37f, life) / life;          /* 0..1 over its rise */
        float x = cx + (float)((i * 5) % 7 - 3) * ICON_PX + sinf(time * 5.0f + (float)i * 2.1f) * ICON_PX;
        float y = ICON_BASE - 7.0f * ICON_PX - t * 5.0f * ICON_PX;   /* stays inside the panel */
        DrawRectangleRec((Rectangle){ floorf(x / ICON_PX) * ICON_PX, floorf(y / ICON_PX) * ICON_PX, ICON_PX, ICON_PX },
                         Fade(HOT[i % 3], a * (1.0f - t)));
    }
}

int queue_update(void)
{
    if (IsKeyPressed(KEY_ESCAPE))
        return 1;
    return ui_clicked(LEAVE);
}

void queue_draw(const player_profile *p, float time)
{
    const char *dots = "..." + (3 - (int)(time * 2.0f) % 4); /* "", ".", "..", "..." */
    Font font = GetFontDefault();
    /* Measured with all three dots so the words don't shift as dots come and go. */
    float w = MeasureTextEx(font, "FINDING A FOE...", 40.0f, 4.0f).x;
    float a = clamp01(time / FADE_IN);
    float x = floorf((SCREEN_W - w) / 2.0f);
    float col = STATS.width / 4.0f;

    backdrop_draw(time);

    DrawTextEx(font, TextFormat("FINDING A FOE%s", dots), (Vector2){ x - 3.0f, TITLE_Y + 3.0f }, 40.0f, 4.0f, UI_INK);
    DrawTextEx(font, TextFormat("FINDING A FOE%s", dots), (Vector2){ x, TITLE_Y }, 40.0f, 4.0f, UI_CREAM);
    shadow_text(p->nick, SCREEN_W / 2.0f, NICK_Y, 30.0f, WHITE, 1.0f);

    ui_panel(STATS, a);
    /* ~9 frames a second, A B A C. */
    stat(&FLAME[(const int[]){ 0, 1, 0, 2 }[(int)(time * 9.0f) % 4]], p->streak, p->known, "STREAK", UI_GOLD,     STATS.x + col * 0.5f, a);
    embers(STATS.x + col * 0.5f, time, a);
    stat(&CROWN,  p->wins,   p->known, "WINS",   UI_LAVENDER, STATS.x + col * 1.5f, a);
    stat(&SHIELD, p->draws,  p->known, "DRAWS",  UI_CREAM,    STATS.x + col * 2.5f, a);
    stat(&SKULL,  p->losses, p->known, "LOSSES", UI_CORAL,    STATS.x + col * 3.5f, a);
    /* Thin dividers between the columns. */
    for (int i = 1; i < 4; i++)
        DrawRectangle((int)(STATS.x + col * (float)i), (int)STATS.y + 14, 2, (int)STATS.height - 28, Fade(WHITE, 0.10f * a));

    ui_button(LEAVE, "LEAVE", font, 30.0f, &EXIT, (Color){ 118, 92, 182, 255 }, (Color){ 64, 42, 108, 255 }, a);
}
